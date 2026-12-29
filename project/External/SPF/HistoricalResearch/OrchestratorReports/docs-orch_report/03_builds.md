# 03 — Разбор логов прошлых сборок UE/UBT (шаг A3, задача #003b)

Дата разбора: 2026-12-06. Источник: `C:/Temp/ue-runs/build-*.log` — **273 лога** за
2026-11-29 … 2026-12-06 (более старых логов на диске нет). Все сборки запущены через
`tools/ue/build_ue.ps1`: цель **GameEditor Development Win64**, проект
`C:/Users/Hasee/Desktop/projekt/Game/Game/Game.uproject` (правильный, не устаревший корневой).

Метод: пакетный скан `.qwen/tmp/a3_scan.ps1` → полный дамп `.qwen/tmp/a3_builds_scan.txt`
(строка на лог: Result, время, up-to-date/compiled, ошибки по файлам, первые 5 строк ошибок).
Ошибки считаются **по файлам, не по строкам** (правило AGENTS §2). Кириллица в старых логах
искажена кодировкой консоли (`?????`) — это отображение при записи лога, коды ошибок и
идентификаторы читаемы; смысл восстановлен по коду C#### и имени символа.

## 1. Итог

| Результат | Кол-во |
|---|---|
| `Result: Succeeded` | **236** |
| `Result: Failed (OtherCompilationError)` | **36** |
| Без строки Result (обрыв на стадии UHT) | **1** |
| Ошибок линковки (LNK), крашей UBT, BUSY | **0** |
| Непустых `.log.err` (stderr UBT) | **0 из 273** |

Подневно:

| День | Всего | OK | Failed | Без Result | up-to-date |
|---|---|---|---|---|---|
| 2026-11-29 | 17 | 13 | 4 | 0 | 0 |
| 2026-11-30 | 40 | 34 | 6 | 0 | 0 |
| 2026-12-01 | 27 | 22 | 5 | 0 | 0 |
| 2026-12-02 | 52 | 39 | 13 | 0 | 2 |
| 2026-12-03 | 33 | 27 | 5 | 1 | 8 |
| 2026-12-04 | 10 | 9 | 1 | 0 | 1 |
| 2026-12-06 | 94 | 92 | 2 | 0 | 90 |

Картина: все 36 падений — **ошибки компиляции в коде проекта** (преимущественно тестовые
.cpp и MaterialLab/Slice-код), каждая серия закрыта ближайшей успешной сборкой. Ни одного
падения из-за инфраструктуры UBT, линковки или настроек Target. Пункты брифа про
`BuildSettingsVersion.V7` и т.п. в логах **не подтверждаются**: ни одной ошибки, связанной с
BuildSettingsVersion, в 273 логах нет (проект на `Latest`, собирается зелёно).

## 2. Все 36 падений: первая ошибка и закрытие

Пути сокращены: `Game/Source/Game/...` = `C:/Users/Hasee/Desktop/projekt/Game/Game/Source/Game/...`.
«Закрыт» = ближайший последующий лог с `Result: Succeeded` (все логи в `C:/Temp/ue-runs/`).

### 2026-11-29 (4)

| Лог | Первая ошибка | Закрыт |
|---|---|---|
| build-20261129-111908 | `Levels/DebrisInheritanceTests.cpp(204)`: C2065 `FRuneGcCutResult` необъявлен (8 строк, 1 файл) | 111937 |
| build-20261129-115845 | `Levels/MaterialLabFixtureTests.cpp(48)`: C2838/C2065 `ApplicationContextMask` (флаг удалён в UE 5.8); далее C2039 `FMaterialProfile::Material` (8 строк, 1 файл) | 120443 |
| build-20261129-143615 | `Levels/MaterialLabGameMode.cpp(62)`: C2672 `UWorld::SpawnActor` нет перегрузки; `Levels/MaterialLabHeatPad.cpp(135)`: C2039 `MaterialId` не член `FMaterialProfile` (4 строки, 2 файла) | 154950 (через ещё одно падение) |
| build-20261129-144136 | `Levels/MaterialLabHeatPad.cpp(136)`: C2039 `Material` не член `FMaterialProfile` | 154950 |

### 2026-11-30 (6)

| Лог | Первая ошибка | Закрыт |
|---|---|---|
| build-20261130-112425 | `Levels/MaterialLabPhaseTests.cpp(156)`: C2039 `GetTimeSeconds` не член `CreatureFightFixture::FWorld` | 112456 |
| build-20261130-130854 | `Levels/MaterialLabVisualTests.cpp(148)`: C2672 `TestNotNull` нет перегрузки | 131253 |
| build-20261130-152612 | `Levels/MaterialLabFixture.cpp(293)`: C2660 `GetActorBounds` не принимает 1 аргумент; `Levels/MaterialLabRebuildTests.cpp(39)`: C2661 `LoadPackage` не принимает 2 аргумента (7 строк, 2 файла) | 152714 |
| build-20261130-175205 | `Levels/MaterialLabGameMode.cpp(300)`: C4458 затенение `Owner` (warning-as-error) | 175429 |
| build-20261130-203101 | `Runes/SliceGeometryTests.cpp(8)`: C4430 отсутствует спецификатор типа перед `MakeCube` (33 строки, 1 файл) | 204013 (через повтор) |
| build-20261130-203743 | тот же `SliceGeometryTests.cpp(17)`: C4430 `MakeCube` (33 строки, 1 файл) | 204013 |

### 2026-12-01 (5)

| Лог | Первая ошибка | Закрыт |
|---|---|---|
| build-20261201-094257 | `Levels/MaterialLabSliceBody.cpp(573)`: C2065 `FSliceCutLedger` необъявлен | 094455 |
| build-20261201-125648 | `Levels/FieldMatrixTests.cpp(18)`: fatal C1083 не открывается `Materials/MaterialData.h` | 130349 (через 3 падения) |
| build-20261201-130146 | `Levels/FieldMatrixTests.cpp(240)`: C2039 `TickReactions` не член `UMaterialContactReactions`; `RegisterBody`/`SetVoltage`/`SetGrounded` не члены `UEMNetworkSubsystem` (28 строк, 1 файл) | 130349 |
| build-20261201-130253 | `Levels/FieldMatrixTests.cpp(276)`: C3861 `MakeSoilProfile` не найден | 130349 |
| build-20261201-130318 | `Levels/FieldMatrixTests.cpp(279)`: C2039 `SpecificHeatSolid_JPerKgK` не член `FMaterialProfile` | 130349 |

### 2026-12-02 (13)

| Лог | Первая ошибка | Закрыт |
|---|---|---|
| build-20261202-130335 | `Runes/SliceRouter.cpp(293)`: C2143 синтаксис «)» перед «{». **123 строки / 11 файлов, из них 8 — заголовки движка** (Character.h, RootMotionSource.h, Iris…) — unity-каскад, корень один: SliceRouter.cpp | 130653 (через 2 падения) |
| build-20261202-130535 | `Runes/SliceRouter.cpp(303)`: C2059 «)» (106 строк / 12 файлов, тот же каскад) | 130653 |
| build-20261202-130614 | `Levels/MaterialLabSliceBody.cpp(764)`: C2144 «void» должен следовать за «;» | 130653 |
| build-20261202-131330 | `Levels/CompoundGeometryTests.cpp(219)`: C2662 `GetBodySetup` на const `UProceduralMeshComponent` | 131424 (через повтор) |
| build-20261202-131355 | идентичный повтор 131330 | 131424 |
| build-20261202-140107 | `Runes/SliceGeometryTests.cpp(407)`: C2065 `FCompound` необъявлен | 140129 |
| build-20261202-150136 | `Levels/CompoundGeometryTests.cpp(635)`: C2065 `bPrismBound` необъявлен | 150204 |
| build-20261202-153227 | `Levels/MaterialLabTreeBirthTests.cpp(131)`: C2248 `AActor::bHidden` — private | 153337 |
| build-20261202-153641 | `Levels/MaterialLabTreeBirthTests.cpp(316)`: C2039 `DumpPieceBirth` не член `MaterialLabTreeBirth` | 153702 |
| build-20261202-155321 | `Levels/MaterialLabSliceBody.cpp(648)`: C2039 `GetLinearVelocity` не член `FBodyInstance` | 155343 |
| build-20261202-163526 | `Levels/MaterialLabTreeBirthTests.cpp(582)`: C2039 `LogTreeCutCell`; C2065 `ECC_Physics`; C2027 `FOverlapResult` (4 строки, 1 файл) | 163705 (через повтор) |
| build-20261202-163642 | `Levels/MaterialLabTreeBirthTests.cpp(620)`: C2065 `ECC_Physics` | 163705 |
| build-20261202-164219 | `Levels/MaterialLabTreeBirthTests.cpp(509)`: C3861 `PieceBaseZ` не найден | 164242 |

### 2026-12-03 (5 + 1 обрыв)

| Лог | Первая ошибка | Закрыт |
|---|---|---|
| build-20261203-131931 | `Engine/.../FormatStringSanErrors.inl(39)`: C2338 static_assert «not enough arguments to format string» — вызов в проекте: `UE_LOG(LogTemp, Display, TEXT("TRYS_REJ at %d"))` без аргумента | 132004 |
| build-20261203-133155 | `Runes/RuneCasterComponent.cpp(502)`: C2018 неожиданный символ `0x60` (обратная кавычка в строке — порча при правке) | 133533 |
| build-20261203-134141 | `Runes/RuneCasterComponent.cpp(113)`: C2018 `0x60`, тот же класс порчи | 134515 |
| build-20261203-135344 | C4702 «недостижимый код» как ошибка: `Runes/SliceRouter.cpp(209,212,217…)` + 8 заголовков движка (Array.h, Vector.h, Actor.h…) — unity-каскад (34 строки / 9 файлов) | 135837 |
| build-20261203-182132 | `Runes/WaterSphCore.cpp(129)`: C4459 затенение `Pi` (warning-as-error) | 182359 |
| build-20261203-123504 | **Обрыв**: 709 байт, лог кончается на «UHT compiled-in object format Default», строки Result нет — процесс прерван/убит на стадии UHT, не ошибка кода | 123842 |

### 2026-12-04 (1)

| Лог | Первая ошибка | Закрыт |
|---|---|---|
| build-20261204-133126 | `Runes/WaterSphCore.cpp(130)`: C2664 лямбда `ResolveBoundary` не конвертирует аргумент 1 в `float&` (3 строки, 1 файл) | 133234 |

### 2026-12-06 (2)

| Лог | Первая ошибка | Закрыт |
|---|---|---|
| build-20261206-142751 | `Levels/PlayRoomTests.cpp(375,381)`: C2248 `URuneActiveBodyBudget::MaxActiveBodies` — protected (2 строки, 1 файл) | 143019 (через повтор) |
| build-20261206-142936 | идентичный повтор 142751 | 143019 |

## 3. Классы ошибок (по частоте файлов-источников)

1. **C2065/C2039/C3861** — необъявленные идентификаторы / отсутствующие члены: тестовый код
   отставал от API (`FMaterialProfile`, `UEMNetworkSubsystem`, `FBodyInstance`, namespace
   `MaterialLabTreeBirth`). Самая частая причина.
2. **C2660/C2661/C2662/C2672/C2664** — неверные аргументы/перегрузки API UE 5.8
   (`SpawnActor`, `LoadPackage`, `GetActorBounds`, `TestNotNull`, const `GetBodySetup`).
3. **Синтаксис после правок** — C2143/C2059/C2144/C2018 (SliceRouter.cpp, RuneCasterComponent.cpp):
   в двух случаях обратная кавычка `0x60` внутри строки — след якорной замены.
4. **Warning-as-error** — C4458/C4459 (затенение `Owner`, `Pi`), C4702 (недостижимый код).
5. **Unity-каскады**: 3 падения (20261202-130335/130535, 20261203-135344) дают десятки строк
   ошибок в заголовках ДВИЖКА — это жертвы блоба, корень каждый раз один проектный файл.
   Подтверждает правило AGENTS §3: считать по файлам и не трогать чужие символы.

Ни в одном логе нет `error LNK`, `C2872`, крашей UBT или BUSY — инфраструктура сборки за
всю историю стабильна.

## 4. Аномалии, не являющиеся падениями

- `build-20261203-132045.log` и `build-20261203-132521.log`: строка `ERROR: Exhausted all retries!`
  при итоговом `Result: Succeeded` — нефатальный ретрай (UBA/инструментальный), сборка зелёная.
- Единственные warning'и UBT во всех логах — косметические: `Game.uproject does not list plugin
  'GameplayAbilities' … 'Fracture'` (модуль Game зависит, .uproject не перечисляет). На сборку не влияют.
- 2026-12-06 после 14:30 все 90 сборок — `Target is up to date` (~2 с): регрессионные прогоны
  гоняли тесты на неизменном DLL. Последняя реальная компиляция дня — build-20261206-143019
  (закрыла PlayRoomTests), до неё build-20261206-123217 (199.55 с, Succeeded).

## 5. Тестовые прогоны (сопутствующая справка)

В `C:/Temp/ue-runs` лежит 231 пара `tests-*.out/.err` (+ `tests-game-20261206-144536.out` —
`-game`-раннер ClientContext). **Все `.out` — 1107 байт одинаковой болванки stdout
UnrealEditor-Cmd, вердиктов тестов там нет.** Результаты тестов надо брать из
`Game/Saved/Automation/run-<stamp>/index.json` и `Game/Saved/Logs/Tests-<stamp>.log`
(так устроен `build_ue.ps1`). Разбор тестовых вердиктов — вне шага A3.

## 6. Вывод для шага A4 (контрольная сборка)

Свежее состояние на момент разбора: последний лог `build-20261206-160859.log` —
`Result: Succeeded`, up-to-date, 0 ошибок. Красных сборок в истории 36, все закрыты;
незакрытых компиляционных дефектов по логам нет. Ожидание для контрольной сборки —
зелёная (up-to-date либо перекомпиляция без ошибок); пункты брифа про V7/deprecated
логами не подтверждены и правками к зелёному коду не являются.
