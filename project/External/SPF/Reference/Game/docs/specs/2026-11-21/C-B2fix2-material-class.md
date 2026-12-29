# Спека C / B2-fix2 — комната: 3/4 класса материалов, найти недостающий

Ты — одноразовая подсессия, один гейт (продолжение B2-fix с новым evidence).
Пишешь код своей зоны. НЕ собираешь, НЕ коммитишь, НЕ гоняешь тесты, НЕ запускаешь
редактор, НЕ сканируй репо.

## Зона владения
C:\Users\Hasee\Desktop\projekt\Game\Game\Source\Game\Levels\PlayRoomGameMode.h/.cpp,
Levels\PlayRoomTests.cpp. Помощники с префиксом PlayRoom*.

## Новое evidence (run-20261121-170153, Tests-20261121-170153.log:2551,2577,2596)
Фикс AssetRegistry СРАБОТАЛ: лог «PlayRoomLoadMaterials: 3/4 material classes found,
4402 registry assets under /Game/SangiusTerra/Data/Materials». Реестр полон,
но ОДИН из 4 требуемых классов не находится → BuildPlayRoom()==false → все 3 теста Fail.
Прежняя гипотеза (реестр не готов) ЗАКРЫТА, не повторять.

## Читать разрешено
- Levels\PlayRoomGameMode.cpp (свой) — какие 4 класса ищет PlayRoomLoadMaterials,
  по какому полю/фильтру (PhysicalType? имя ассета? путь?)
- Materials\MaterialRegistrySubsystem.h/.cpp, Data\MaterialData.h (read-only)
- Data\RuneDataParityTests.cpp (read-only, образец резолва)
- Скилл фикстур: C:\Users\Hasee\Desktop\projekt\Game\.qwen\skills\ue-test-fixture-idioms.md

## Задача
1. ТОЧНО установить, какой класс из 4 не находится и почему: ассет такого
   PhysicalType отсутствует в реестре? фильтр по имени/пути не совпадает?
   класс ищется по неверному значению enum? Диагностика по коду + данным реестра,
   не угадывать. Две попытки максимум на гипотезу (ANTI-LOOP).
2. Минимальный фикс в своей зоне. Если корень — отсутствие/имя ассета (чужая зона
   Data/Content) → STATUS: needs-api + точное имя/путь недостающего ассета.
3. Assert'ы 3 гейтов НЕ ослаблять: Game.Levels.PlayRoomLoads / PlayRoomMaterials /
   PlayRoomMonsters. Семантика B2 сохраняется (2000×2000 uu, 5 классов, 3 монстра, 4 GC-якоря).
4.KNOWN: первый FlushAsyncLoading в прогоне занимает ~28 с (765 пакетов) — это
   стоимость загрузки, не баг; не «оптимизировать».

## Правила
- НЕ читай CANON.md, MASTER-PLAN.md, STATUS.md, docs/ (кроме этой спеки).
- Правки >10 КБ — только safe_replace.ps1 (C:\Users\Hasee\Desktop\projekt\Game\tools\ue\safe_replace.ps1),
  многострочные якоря — через временный .ps1-файл. Массовые regex запрещены.
- Стоп-лосс: 5 запросов (+3 один раз). Отчёт ровно 4 строки, код в чат не выводить.

## Отчёт
STATUS: done | blocked | needs-api
FILES: <изменённые файлы>
TESTS: Game.Levels.PlayRoomLoads+Game.Levels.PlayRoomMaterials+Game.Levels.PlayRoomMonsters
NOTE: ≤1 строка (какой класс отсутствовал и доказанный корень)