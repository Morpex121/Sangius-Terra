# Спека C / B2-fix — комната не строится: lookup материалов в automation

Ты — одноразовая подсессия, один гейт. Пишешь код своей зоны. НЕ собираешь,
НЕ коммитишь, НЕ гоняешь тесты, НЕ запускаешь редактор, НЕ сканируй репо.

## Зона владения
C:\Users\Hasee\Desktop\projekt\Game\Game\Source\Game\Levels\PlayRoomGameMode.h/.cpp,
Levels\PlayRoomTests.cpp (существующие файлы B2). Помощники с префиксом PlayRoom*.

## Доказанный провал (run-20261120-172930, лог Tests-20261120-172930.log)
Все 3 теста Fail на одном корне: BuildPlayRoom() == false («materials не найдены
в ассетах», PlayRoomTests.cpp:73/123/197). В логе: FlushAsyncLoading занял 25 секунд
(12:31:12→12:31:37) перед падением теста — AssetRegistry/загрузка ассетов в
automation-процессе не готова или путь/фильтр поиска неверен. Компиляция зелёная.

## Читать разрешено
- Levels\PlayRoomGameMode.cpp (свой), Materials\MaterialRegistrySubsystem.h/.cpp (read-only:
  как реестр ищет ассеты, готов ли к automation), Data\MaterialData.h
- Образец работы с ассетами в automation: Data\RuneDataParityTests.cpp (read-only,
  baseline-пины зелёные — как они резолвят 44 ассета рун)
- Скилл фикстур: C:\Users\Hasee\Desktop\projekt\Game\.qwen\skills\ue-test-fixture-idioms.md

## Задача
1. Диагностировать ТОЧНО: почему GetMaterialData/BuildPlayRoom не находит материалы
   (AssetRegistry не просканирован в commandlet? неверный путь /Game/SangiusTerra/Data/Materials?
   фильтр класса? синхронная загрузка?). Две попытки максимума на гипотезу (ANTI-LOOP).
2. Минимальный фикс в своей зоне: дождаться готовности AssetRegistry
   (IAssetRegistry::WaitForCompletion / SearchAllAssets(true) — точный API сверить
   с заголовком) ИЛИ прямой LoadObject по известным путям ассетов (4402 существуют,
   сверка MAT-R3 завершена) — выбрать доказанный путь, не угадывать.
3. Assert'ы 3 гейтов НЕ ослаблять: Game.Levels.PlayRoomLoads / PlayRoomMaterials /
   PlayRoomMonsters. Комната 2000×2000 uu, 5 классов материалов, 3 монстра CR4 с root,
   4 GC-якоря — семантика B2 сохраняется.
4. Если корень вне зоны (реестр/ассеты) — STATUS: needs-api + что именно.

## Правила
- НЕ читай CANON.md, MASTER-PLAN.md, STATUS.md, docs/ (кроме этой спеки).
- Правки >10 КБ — только safe_replace.ps1 (C:\Users\Hasee\Desktop\projekt\Game\tools\ue\safe_replace.ps1);
  многострочные якоря — через временный .ps1-файл (cmd искажает inline).
- Стоп-лосс: 5 запросов (+3 один раз). Отчёт ровно 4 строки, код в чат не выводить.

## Отчёт
STATUS: done | blocked | needs-api
FILES: <изменённые файлы>
TESTS: Game.Levels.PlayRoomLoads+Game.Levels.PlayRoomMaterials+Game.Levels.PlayRoomMonsters
NOTE: ≤1 строка (доказанный корень)