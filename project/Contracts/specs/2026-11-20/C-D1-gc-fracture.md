# Спека C / D1 (PH3a) — GC-разрушение объектов, данные управляют порогом

Ты — одноразовая подсессия, один гейт. Пишешь код и тесты своей зоны. НЕ собираешь,
НЕ коммитишь, НЕ гоняешь тесты, НЕ сканируй репо. Редактор уже запущен оркестратором —
Monolith-инструменты разрешены для авторинга GC-ассетов (как и B1).

## Зона владения (писать ТОЛЬКО здесь)
C:\Users\Hasee\Desktop\projekt\Game\Game\Source\Game\Materials\Fracture* (новые файлы):
- Materials\FractureGC.h/.cpp — решение о разрушении + GC-спавн с cap
- Materials\FractureGCTests.cpp — тесты
Помощники с префиксом FractureGC*. GC-ассеты в Content — через Monolith/редакторный API.

## Конфиг уже сделан оркестратором (НЕ повторять)
- Game.uproject: GeometryCollectionPlugin включён (beta, тянет ChaosSolverPlugin/Fracture/PlanarCut).
- Game.Build.cs: GeometryCollectionEngine добавлен; GeometryCollectionEditor — под bBuildEditor.
- Плагины подхватятся новым процессом UnrealEditor-Cmd при прогоне тестов.

## Читать разрешено (read-only)
- Materials\MaterialProfile.h (strength, BrittlenessResponse: Constant/IncreasesWhenHeated/DecreasesWhenHeated),
  Materials\MaterialStateComponent.h (Profile, температура), Materials\MaterialContactReactions.h
- Runes\FieldState.h (FEnvironmentState.FractureThreshold), Data\MaterialData.h
- FCastResult — точечный grep «struct FCastResult» (один символ), затем чтение найденного заголовка:
  поля FieldState, ThermalShock, bFractured, bHeal
- Runes\RuneRoomSparseVoxel.h (terrain — ТОЛЬКО чтение, никогда не писать)
- Levels\PlayRoomGameMode.h (GC-якоря комнаты)
- Публичные заголовки движка GeometryCollectionEngine/Editor — точечно для сигнатур.
- Скилл фикстур (ОБЯЗАТЕЛЬНО перед тестами):
  C:\Users\Hasee\Desktop\projekt\Game\.qwen\skills\ue-test-fixture-idioms.md

## Правила
- НЕ читай CANON.md, MASTER-PLAN.md, STATUS.md, docs/ (кроме этой спеки).
- НЕ трогай Runes/* (воксельный путь [Fehu,Isa] работает — не ломать), Levels/* (B2 готов),
  Physics/*, ThermalPropagationSubsystem.*, MaterialContactReactions.* (чужие писатели).
- Чужой файл не править → STATUS: needs-api.
- Правки >10 КБ — только safe_replace.ps1 (C:\Users\Hasee\Desktop\projekt\Game\tools\ue\safe_replace.ps1).
  Массовые regex запрещены. using namespace — только внутри функции.
- Стоп-лосс: 5 запросов (+3 один раз от основной). Исследование внутри гейта запрещено.
- Assert'ы не ослаблять. Отчёт ровно 4 строки, код в чат не выводить.

## Модель (канон учтён, не пересматривать)
F1 решён человеком: ГИБРИД — Geometry Collections для объектов, воксели для terrain.
1. Решение о разрушении объекта: bFractured из FCastResult И порог из данных материала
   при текущей T: strength / FractureThreshold / BrittlenessResponse.
   BrittlenessResponse semantics: Constant → порог не зависит от T;
   IncreasesWhenHeated → с ростом T материал хрупче (эффективный порог ниже);
   DecreasesWhenHeated → с ростом T порог выше. Если в существующем коде реакций уже
   есть семантика — переиспользовать её (read-only), не изобретать вторую.
2. strength трактовать КАК ЕСТЬ (текущая семантика каст-разрушения). Разделение
   сжатие/растяжение — D5, вопрос человеку, здесь НЕ переинтерпретировать.
3. При разрушении: спавн UGeometryCollectionComponent (RestCollection из ассета),
   ЖЁСТКИЙ cap обломков на объект (константа в C++, например 32; cap проверять тестом).
4. Terrain-воксели (RuneRoomSparseVoxel) НЕ трогать вообще — ни записи, ни удаления.
5. Числа в C++; Blueprint только отображает.

## Тесты (написать, основной прогонит сам) — Materials\FractureGCTests.cpp
- Game.Materials.FractureThreshold — удар ниже порога: объекта цел; выше: разрушен (bFractured+данные)
- Game.Materials.BrittlenessTemperature — IncreasesWhenHeated/DecreasesWhenHeated меняют
  исход при одной и той же нагрузке и разных T (из данных, не из имени материала)
- Game.Materials.FragmentBound — cap обломков соблюдён даже при большом входе (<= константы)
- Game.Materials.TerrainUntouched — состояние terrain-вокселей идентично до/после разрушения объекта
Фикстуры: скилл целиком (scene-frame, ++GFrameCounter, dt=0.1, root-компоненты,
уникальные имена миров, NotifyBeginPlay). GC-ассет: создать из куба редакторным API
в тесте (EditorContext) или через Monolith; если пайплайн авторинга недоступен в
automation — STATUS: blocked + что установлено (не подменять GC заглушкой молча).

## Отчёт (ровно 4 строки)
STATUS: done | blocked | needs-api
FILES: <изменённые файлы>
TESTS: <точные имена тестов через +>
NOTE: ≤1 строка