# HANDOFF-KIMI — переезд в Kimi Code

## Актуальное состояние координатора — 2026-11-17 12:12 +05:00

- Базовая сборка main подтверждена: RESULT=0 BUILD_OK, C:/Temp/ue-runs/build-20261117-092815.log. Полный regression не запускался.
- CR1/CR2 остаются pass. CR3 по-прежнему не принят после RESULT=12 в run-20261117-092029 (Soil на 3000 uu стал SaltPanSoil); CR3/CR4 в этой линии не продолжались.
- CS2 не закрыт. Запуски 092851 и диагностический 094129 вернули RESULT=12 для CasterRitualZeroes и CasterVoidScales. CS2DIAG доказал PlayerCameraManager=null: State=Playing, pawn=(15000,500,300), ViewTarget=PlayerController_0 и CamLoc=(0,0,0), direct trace bHit=0. CacheTime=-1 является sentinel диагностики, не доказательством stale cache. Следующая fixture-гипотеза: SpawnPlayerCameraManager при null; она НЕ проверена. Production trace и assertions не менялись. Evidence: Game/Saved/Logs/Tests-20261117-094129.log:2504-2505,2522-2529; Game/Saved/Automation/run-20261117-094129/index.json. ANTI-LOOP исчерпан.
- Read-only карта подтвердила существующие production-пути Runes/RuneMatrix/RuneCaster/RuneLoadout, материалов 3B, разрушения, L_TestRoom/TestRoomGameMode и rune input. CastPipeline остаётся test-only. Выбраны только два существующих, но не подключённых класса: UChainBuilderWidget и UEnemyComponent. Новых боевых, рунных или UI-подсистем не создавалось.
- INT-UI: APlayerCharacter теперь создаёт существующий ChainBuilder при possession локальным PC, добавляет его в viewport, связывает компоненты, переключает по Tab и блокирует cast при открытом меню. Первая проверка RESULT=1 (UHT private BlueprintReadOnly), вторая RESULT=12 failed=1 total=5: LockedBelow200, FifteenSlots, TruncatesEmpty и PreviewMatchesApply прошли; BlocksAim упал, поскольку fixture PC нелокальный и CreateWidget вернул null. Report Game/Saved/Automation/run-20261117-120309/index.json. Последующий guard IsLocalPlayerController устранил UI error из CombatIntegration; UI после guard НЕ перезапускался по ANTI-LOOP. Следующая fixture должна создать настоящий ULocalPlayer. CS4 остаётся in_progress.
- INT-AI: AEnemyCharacter создаёт существующий UEnemyComponent через CreateDefaultSubobject; CombatIntegration получает его от production enemy вместо ручного NewObject. Запуски 120430 и 120741 вернули RESULT=12. Во втором нет UI/PIE error и нет failed combat assertions, но остаётся LogDataTable Error: DT_RunePresentation имеет несовместимый row type; автоматика помечает тест Fail. Внешняя зависимость: RuneCasterComponent.cpp:438-439, GetAllRows<FRunePresentationRow>. Report Game/Saved/Automation/run-20261117-120741/index.json. L3 переведён в in_progress, гейт не объявлен пройденным; кастер и asset не изменялись.
- Живая проверка комнаты после интеграционных изменений НЕ выполнялась: обе принятые к запуску проверки остановлены по ANTI-LOOP, а сохранённые PIE-скрипты в репозитории отсутствуют. Не выдавать сборку или assertions за зелёный гейт: точные команды завершились RESULT=12. Следующая отдельная сессия должна сначала разрешить внешний DT_RunePresentation row-type mismatch, затем повторить только CombatIntegration; UI и CS2 продолжать независимо с новыми fixture-сессиями.

## Архив состояния — 2026-11-17 09:24 +05:00

- SYNC-0 закрыт и подтверждён: CR1/CR2 pass. Оба CR2 теста в main вернули RESULT=0 TESTS_OK total=2; report Game/Saved/Automation/run-20261116-234500/index.json.
- A1 реализован только в Magic/CastSpeedTests.cpp: активная зарегистрированная UCameraComponent на root pawn, направление +X, контроллер переведён из Spectating в Playing. Production trace и assertions не изменены. Две проверки завершились до запуска тестов: RESULT=1 в C:/Temp/ue-runs/build-20261117-090341.log (неверный include, исправлен) и RESULT=1 в C:/Temp/ue-runs/build-20261117-090536.log (чужая утечка макросов StellarPhysics). CS2 остаётся in_progress; после последующей зелёной сборки тесты A1 не перезапускались из-за ANTI-LOOP.
- B1 реализован в Creature/*: UEcologicalEffectSubsystem, OnDeath-listener, canonical Devourer effect и Game.Creature.EcologicalSalt. Первая проверка RESULT=1 (build-20261117-091649.log, внешний unity-блокер). Вторая собрала GameEditor, но тест вернул RESULT=12: Soil outside 20 m expected Soil, actual SaltPanSoil. Test log Game/Saved/Logs/Tests-20261117-092029.log; report Game/Saved/Automation/run-20261117-092029/index.json. CR3 open, CR4 заблокирован зависимостью.
- BUILD-FIX-1 изменил только Physics/StellarPhysics.cpp: push/pop для UENUM, USTRUCT, GENERATED_BODY, UPROPERTY, GAME_API и undef маркера. Общая сборка C:/Temp/ue-runs/build-20261117-092029.log завершилась Result: Succeeded.
- Обе линии A1/B1 остановлены после двух неудачных проверок. Для следующей сессии: сначала найти причину преобразования Soil на 3000 uu и исправить CR3 без ослабления assertions; CS2 требует отдельной новой проверки после остановки ANTI-LOOP. CS3/CS4 ждут CS2, CR4 ждёт CR3. Независимые FI1/PA1 не начаты.

## История SYNC-0 — 2026-11-16 23:45 +05:00

- SYNC-0 завершён: пять точечных unity-исправлений RuneRoom, CR2 DispatchBeginPlay и fixture-изменения CastSpeedTests перенесены из CS2-work без wholesale copy. RuneCasterComponent не изменён.
- CR1 и CR2: pass. В основном репозитории Game.Creature.DropChance и Game.Creature.DropBlockedByConstraint прошли с RESULT=0 TESTS_OK total=2. Build log: C:/Temp/ue-runs/build-20261116-234500.log. Test log: C:/Users/Hasee/Desktop/projekt/Game/Game/Saved/Logs/Tests-20261116-234500.log. Report: C:/Users/Hasee/Desktop/projekt/Game/Game/Saved/Automation/run-20261116-234500/index.json.
- CS1: pass. CS2: in_progress. CasterRejectsLong проходит в CS2-work; CasterRitualZeroes и CasterVoidScales падают из-за trace miss с CamLoc=(0,0,0). SetViewTarget и SetControlRotation не помогли. Игровую трассировку не менять.
- Следующие независимые задачи: A1 — явная UCameraComponent только в Magic/CastSpeedTests.cpp; B1 — CR3 EcologicalEffectSubsystem только в Creature/*. Сборки выполняются последовательно.
- Ниже сохранён исторический журнал на 21:10. При противоречии новее этот блок и gate-JSON.

Состояние на 2026-11-16 21:10 +05:00. Проект: Sangius Terra, Unreal Engine 5.8, C++.
Корень git: `C:\Users\Hasee\Desktop\projekt\Game`. UE-проект: `...\Game\Game`.

**Читай в этом порядке:** `AGENTS.md` (правила, короткий) → этот файл →
`Game\docs\CANON.md` раздел 15 → `Game\docs\IMPLEMENTATION-PLAN-CPP.md`.

---

## 0. Первое действие в новой сессии

```
powershell -ExecutionPolicy Bypass -File tools\ue\build_ue.ps1
```

Ожидаемо `RESULT=0`. Если нет — смотри раздел 6, там точка отката.

Потом — раздел 4, пункт 1 (CS2). Это единственная задача, которая блокирует две другие.

---

## 1. Что сделано в этой сессии

| Что | Доказательство |
|---|---|
| Сборка `GameEditor` зелёная | `RESULT=0`, `C:\Temp\ue-runs\build-20261116-194055.log` |
| Найдена причина 84 ложных ошибок | `Game\Saved\UnrealBuildTool\BuildConfiguration.xml`, в git |
| Исправлены unity-конфликты в 9 файлах | коммит `4234949f` |
| Защита от потери файлов | `tools\ue\safe_replace.ps1`, `tools\ue\snapshot.ps1` |
| `.gitignore` починен | 11 файлов сборки убраны из индекса |
| Канон: раздел 15 | `Game\docs\CANON.md` |
| Правила для агентов | `AGENTS.md` (новый) |
| Рецепты кодеров перенесены в репозиторий | `Game\docs\agents\C6,C8,C10` |

### Главное открытие: 84 из 133 ошибок были ложными

Предыдущий хендофф утверждал, что сломаны два тестовых файла. В логе
`build-20261116-172909.log` было 133 ошибки в десяти файлах, шесть из них боевые.

Причина большей части: **UBT перешёл в adaptive non-unity build по `git status`**.
Как только в папке появился репозиторий, UBT стал выдёргивать каждый незакоммиченный
`.cpp` из его unity-блоба и собирать отдельно. Десять файлов модуля `Game` никогда не
собирались вне unity и не несут своих транзитивных include — они падали с
`C2872`/`C2084`/`C2011`, которые не являются ошибками кода.

Лечится `bUseAdaptiveUnityBuild=false`. **Этот файл не трогать.**

Второй слой: пересборка блобов сдвинула соседство файлов, и в один translation unit
попали одноимённые помощники из анонимных namespace плюс протёкшие `using namespace`.

### Что именно исправлено в коде

| Файл | Правка |
|---|---|
| `RuneRoomSparseFractureTest.cpp` | 14× `EFailure::` → `RuneRoomSparseFracture::EFailure::` (это enum фрактуры, не Voxel — `RuneRoomSparseVoxel::EFailure` вообще не существует); лямбда `CheckReject` принимает квалифицированный тип; `MaxCells` → `RuneRoomSparseVoxel::MaxCells` |
| `RuneRoomMeshJobsTest.cpp`, `RuneRoomFractureDispatch.Test.cpp`, `RuneRoomMeshPublishIntegrationTest.cpp` | `EResult` → `RuneRoomSparseVoxel::EResult`; `EFailure`/`FResult` → `RuneRoomMeshJobs::` |
| `RuneRoomMeshJobs.cpp` | `EResult` → `RuneRoomSparseVoxel::EResult` |
| `RuneRoomSourceIntegration.Test.cpp`, `RuneRoomSourcePreparation.cpp` | `FResult` → `RuneRoomVoxelSource::FResult` (конфликт с `RuneRoomPairImpact::FResult`) |
| `ThermalPropagationSubsystem.cpp` | помощники получили префикс `Thermal*`: `FindPrimitive` конфликтовал с `MaterialContactReactions.cpp` |
| `RuneLocomotionBindings.cpp` | `GetEim` → `LocomotionGetEim`: конфликт с `RuneInputRuntimeBindings.cpp` |
| `RuneInputVariantADedupTest.cpp` | `SlotActionPaths`/`SlotKeys` → `DiskSlot*`: `C4459`, тень на глобальные массивы |
| `RuneCasterComponent.cpp` | `CastAtCursor` повторно ищет `Loadout`, если кэш из `BeginPlay` пуст |

---

## 2. Две потери файлов и одна порча за день — системная проблема

| Время | Файл | Что стало |
|---|---|---|
| 15:21:47 | `Runes\RuneCasterComponent.cpp` | 25 КБ → 1 байт |
| 15:22 | `Materials\FieldInteractionTests.cpp` | перезаписан; тест `HeatSpreads`, прошедший в 15:12, исчез |
| ~17:30 | `Runes\RuneRoomSparseFractureTest.cpp` | слепая regex-замена `EFailure::` на неверный namespace, 14 мест (исправлено) |

Механизм потерь один: запись файла целиком вместо точечной правки. Связь второй
потери с первой — вывод по времени записи (минута разницы), а не доказанный факт. Кастер восстановлен вручную
(490 строк). **`HeatSpreads` восстановить нечем** — см. раздел 3.

Поэтому в `AGENTS.md` пункт 1 железный: файлы больше 10 КБ целиком не писать, только
`safe_replace.ps1`. Он отказывается работать при неуникальном якоре, сжатии больше 20%,
схлопывании в заглушку и NUL-байтах. Проверен в обе стороны.

---

## 3. FI1 — гейт стоит на тесте, которого больше нет

`Game\Source\Game\Materials\field-gates.json` говорит `FI1: pass`, evidence ссылается на
отчёт. Отчёт настоящий:

```
Saved\Automation\run-20261116-151204\index.json → Game.Materials.HeatSpreads :: Success
```

Но исходника теста **нет ни в рабочем дереве, ни в одном коммите**:
`git log --all -S HeatSpreads` находит только строку в самом `field-gates.json`.
`FieldInteractionTests.cpp` (1869 байт, 15:22) содержит только `Game.Materials.ContactOxidation`.

Вывод: тест существовал, прошёл в 15:12, и через десять минут был уничтожен перезаписью
файла — вместе с кастером.

**Что делать:** либо написать `Game.Materials.HeatSpreads` заново (распространение тепла
между соседними `UMaterialStateComponent`, логика в `ThermalPropagationSubsystem.cpp`,
константы `ThermalTickSeconds=0.25`, `ThermalContactRadius=200`, `ThermalMaxNeighbours=64`),
либо честно перевести FI1 в `open`. Оставлять `pass` без исходника нельзя.

---

## 4. Что делать дальше — по приоритету

### 1. CS2: доказать цену каста (блокирует CS3 и CS4)

Файлы: `Game\Source\Game\Magic\CastSpeedTests.cpp`, при необходимости
`Game\Source\Game\Runes\RuneCasterComponent.cpp`.

Тесты уже написаны. Два падают:

```
Game.Magic.CastLimits.CasterRitualZeroes  — 'twelve rune ritual succeeds' to be true
Game.Magic.CastLimits.CasterVoidScales    — 'impulse succeeds' to be true
Game.Magic.CastLimits.CasterRejectsLong   — проходит
```

`CastAtCursor()` возвращает `false` уже после гейта скорости: цепочка валидна, лимит
проходит, отказ дальше. Порядок проверок в `CastAtCursor`:

1. `!OwnerPawn` — фикстура спавнит `ADefaultPawn` и делает `Possess`, скорее всего ок
2. `!PC` — спавнится голый `APlayerController`
3. `!bHit || !Hit.GetActor()` — трассировка от `GetPlayerViewPoint`

**Главный подозреваемый — третий.** Фикстура (`MakeFixture`, строка ~140) ставит pawn в
`(15000, 500, 300)`, цель `ADummyTarget` — на `+500` по X от него. У голого
`APlayerController` нет `PlayerCameraManager`, и `GetPlayerViewPoint` может вернуть
мировое начало — тогда луч уходит в пустоту.

**Порядок работ:**
1. Доказать, какая проверка отказывает. Кастер уже логирует два случая
   («chain %d exceeds limits», «no URuneLoadoutComponent»), поэтому тишина в логе
   означает отказ на шаге 2 или 3. Добавить по одному `UE_LOG` на ветку.
2. Чинить **фикстуру**, а не игру: задать явную точку зрения или камеру.
3. Трогать `RuneCasterComponent` только если тест докажет его неправоту. Трассировка от
   pawn вместо контроллера — **геймплейное решение**, молча не менять; записать в
   evidence как открытый вопрос.

Не ослаблять assert'ы.

### 2. CR2: тесты выпадения предметов

Файлы: `Game\Source\Game\Creature\*`. Компонент `CreatureDropComponent` готов, нет двух
тестов: `Game.Creature.DropChance`, `Game.Creature.DropBlockedByConstraint`.

Грабли, на которые я уже наступил (не повторяй):
- `UHealthComponent::OnDeath` — **динамический** multicast-делегат, `AddLambda` к нему
  не применить. Нужен слушатель-`UCLASS` с `UFUNCTION`, либо подсчёт заспавненных
  `ACreatureMaterialDrop` через `TActorIterator`.
- `Health` в секции `protected:` (`HealthComponent.h:31`), `ApplyHeal` выходит сразу
  при `IsDead()` — мёртвое существо не оживить. На каждую смерть нужен свежий актор.
- Правило, которое надо подтвердить: материал с гейтом (`TearSilver`=`RequiresIsa`,
  `AncientAlloy`=`WillOnly`) при убийце без тега даёт **1 сырую единицу**, с тегом —
  полный выкаченный счёт.

### 3. CS3: презентация по скорости

Новый `Magic\CastPresentationComponent.h/.cpp`. Impulse 0 с, Cast 0.4 с, Ritual 2.5 с.
Прерывание ритуала уроном: возврат 50% резонанса, Void не тратится.
Тесты: `Game.Magic.Presentation.ImpulseInstant`, `.CastWindow`, `.RitualInterrupt`.

### 4. CS4: меню цепочек 5×3

`UI\ChainBuilder*`. Зависит от `GetLastCastSpeed()` из CS2.
`Game.UI.ChainBuilder.LockedBelow200` уже проходит.

### 5. FI2, FI3 + восстановление FI1

`Materials\Thermal*`, `Materials\Reaction*`. См. раздел 3.

---

## 5. Состояние гейтов (проверено)

```
done:        build-test, infrastructure, linkowner, p5 (Casting), combat,
             data, level, magic, materials, p4, stellar, p3, chem, em
in_progress: cast-speed (CS1 pass, CS2 in_progress, CS3 open, CS4 in_progress)
             creature  (CR1 pass, CR2/CR3/CR4 open)
             field     (FI1 "pass" но без теста, FI2/FI3 open)
blocked:     fix-crash (G1 pass, G2/G3 blocked)
```

**`fix-crash-gates.json` стоит перепроверить.** G2 заблокирован причиной
«отсутствует `FieldState.gen.cpp`, сборка не подтверждена» — это диагностика той эпохи,
когда сборка была сломана. Сейчас сборка зелёная, блокировка может быть устаревшей.

---

## 6. Точки отката

```powershell
# текущая зелёная сборка
git show 4234949f --stat

# если RuneCasterComponent.cpp снова обнулится
git show 4234949f:Game/Source/Game/Runes/RuneCasterComponent.cpp > Game\Source\Game\Runes\RuneCasterComponent.cpp

# состояние до восстановления кастера
git show 877d982e --stat
```

История:

```
0c599cb3 auto: 2026-11-16 19:48:45
47cd7aad docs: correct handoff; CANON 15 build discipline; protection scripts
dca472f0 auto: 2026-11-16 19:44:10
4234949f fix: unity-build ambiguities, EFailure qualifier, named NS helpers; build RESULT=0
2c1511af docs: handoff for next session
500e4799 WIP: recovered RuneCasterComponent, CS2 cost path, materials synced 4400/4402
877d982e baseline: state before RuneCasterComponent recovery
```

---

## 7. Инструменты переехали в репозиторий

Раньше жили только в `C:\Temp` — то есть пропали бы при чистке. Теперь скопированы:

| Путь | Назначение |
|---|---|
| `tools\ue\build_ue.ps1` | сборка и тесты, коды возврата в `AGENTS.md` |
| `tools\ue\safe_replace.ps1` | якорная замена с защитой от усечения |
| `tools\ue\snapshot.ps1` | автокоммит перед сборкой |
| `tools\ue\run_tests.ps1` | прогон тестов отдельно |

Оригиналы в `C:\Temp` оставлены: на них ссылаются рецепты планировщика goose.
**В Kimi Code используй пути `tools\ue\*`.**

---

## 8. Планировщик goose остаётся позади

**Все три задания уже поставлены на паузу** (2026-11-16 21:12, `schedule.json`). Если goose держит расписание в памяти — продублируй паузу в окне Scheduler.
Иначе goose-кодер и Kimi будут писать одни и те же файлы (`CastSpeedTests.cpp`,
`Creature\*`) и драться за мьютекс сборки. Это нарушение правила «один писатель на файл».

Его состояние: `C:\Users\Hasee\AppData\Roaming\Block\goose\data\schedule.json`.
Было 11 заданий (6 копий C7, 4 копии C6, 1 пробник), осталось 3: C10 и C8 активны,
C6 на паузе. Резервные копии рядом: `schedule.json.bak-20261116-201424` и `-205637`.

**Важно:** cron у C8 и C10 разведён по разным минутам (`0,10,20...` против `5,15,25...`),
потому что сборка держит глобальный мьютекс — два одновременных запуска дают `RESULT=11`
и слот сгорает. Если в Kimi Code будет своя параллельность, правило то же: **один
сборщик в один момент**.

Тексты рецептов сохранены в `Game\docs\agents\`. Это описания ролей с правилами
владения файлами — пригодятся как ТЗ, даже без планировщика.

Оговорка: `last_run` у заданий — `10:50`, хотя они не на паузе. Похоже, goose держит
расписание в памяти и правку файла не подхватил. Для переезда это неважно.

---

## 9. Открытые вопросы по игре (нужно решение человека)

1. **Луч каста в тестах** — чинить фикстуру или менять кастер на трассировку от pawn?
   Влияет на геймплей. См. раздел 4, пункт 1.
2. **FI1** — писать `HeatSpreads` заново или переводить гейт в `open`?
3. **Потеря рун при Забвении** — временная или необратимая? Не решено.
4. **Кровь Дракона** — как пробуждается? В коде пока флаг и множитель +50%.
   Отложено до этапов 3–4.
5. Решено и не обсуждается: пороги каста 100/200/400; меню 5×3; ритуал прерывается
   уроном с возвратом 50%.

---

## 10. Быстрая проверка, что всё на месте

```powershell
cd 'C:\Users\Hasee\Desktop\projekt\Game'
git log --oneline -7
(Get-Item Game\Source\Game\Runes\RuneCasterComponent.cpp).Length          # ~15200, НЕ 1
(Get-Item Game\Source\Game\Runes\RuneRoomSparseFractureTest.cpp).Length   # ~47300
Get-Content Game\Saved\UnrealBuildTool\BuildConfiguration.xml             # bUseAdaptiveUnityBuild=false
cd Game\docs\data; python material_pipeline.py                            # 4402, doc agreement: OK
```

Последняя строка требует `set PYTHONIOENCODING=utf-8`, иначе падает на кириллице в выводе.
