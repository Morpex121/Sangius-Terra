# Спека C / D1d — реальные обломки (broken=0) + TerrainUntouched cell accepted

Ты — одноразовая подсессия, один гейт-фикс. Пишешь код своей зоны. НЕ собираешь,
НЕ коммитишь, НЕ гоняешь тесты, НЕ запускаешь редактор, НЕ сканируй репо.

## Зона владения
C:\Users\Hasee\Desktop\projekt\Game\Game\Source\Game\Materials\FractureGCTests.cpp,
Materials\FractureGC.h/.cpp. Помощники с префиксом FractureGC*.

## Evidence (run-20261121-172918, Tests-20261121-172918.log)
Иерархия ПОСТРОЕНА: вариант B дал levels=1 (отброшен), вариант C (manual
Parent/Children) дал transforms=5 levels=2 leafPieces=4 — выбран, краша нет.
FractureThreshold и BrittlenessTemperature — SUCCESS.
1. FragmentBound FAIL (log:2534,2544): «FractureGC FragmentBound: broken=0 of 32» →
   «real fragments broken» false (FractureGCTests.cpp:437). ApplyExternalStrain/
   CrumbleCluster НЕ ломают иерархию C. Гипотезы по очереди (2 попытки макс каждая):
   (а) GC-компонент не инициализирован для симуляции (InitializeMaterials/
   PrepareForSimulation/SetRestCollection порядок, скилл ue-gc-authoring-58.md);
   (б) strain приложен не к тому компоненту/не в том мире/до тика solver'а
   (скилл фикстур п.1: scene-frame обязателен); (в) у кластеров C нет связей
   (connections), которые можно разорвать — иерархия трансформов есть, а физической
   связности нет; тогда ломать нечего, и это evidence для RESEARCH, не фикс вслепую.
2. TerrainUntouched FAIL (log:2561): «cell accepted» false (FractureGCTests.cpp:458) —
   фикстура не смогла добавить воксельную ячейку terrain (RuneRoomSparseVoxel).
   Проверь API добавления ячейки по заголовку RuneRoomSparseVoxel.h (read-only):
   координаты чанка/ячейки, лимиты, нужен ли actor-владелец. Это фикстура, не production.

## Читать разрешено
- ОБА скилла GC: C:\Users\Hasee\Desktop\projekt\Game\.qwen\skills\ue-gc-authoring-58.md,
  ue-gc-hierarchy-58.md (§6 «не подтверждено» — теперь есть evidence: C даёт иерархию,
  но broken=0); скилл фикстур ue-test-fixture-idioms.md
- Runes\RuneRoomSparseVoxel.h (read-only, API ячеек), Materials\MaterialProfile.h (read-only)
- Публичные заголовки GeometryCollectionEngine (GeometryCollectionComponent.h:
  ApplyExternalStrain/CrumbleCluster/InitializeMaterials) — точечно, ≤3 файлов.

## Правила
- НЕ читай CANON.md, MASTER-PLAN.md, STATUS.md, docs/ (кроме этой спеки).
- НЕ трогай Runes/* (voxel только читать), Levels/*, Physics/*, Data/*, MaterialProfile.*.
- Правки >10 КБ — safe_replace.ps1 (C:\Users\Hasee\Desktop\projekt\Game\tools\ue\safe_replace.ps1),
  многострочные якоря — временный .ps1. Массовые regex запрещены. using namespace — внутри функции.
- Assert'ы НЕ ослаблять: FragmentBound требует РЕАЛЬНЫХ обломков (broken>0, cap 32),
  TerrainUntouched требует живую воксельную ячейку и её неизменность после разрушения.
- Стоп-лосс: 5 запросов (+3 один раз). Если ломаемость не достигается — STATUS: blocked
  + что установлено по каждой гипотезе (evidence для RESEARCH-гейта).
- Отчёт ровно 4 строки, код в чат не выводить.

## Отчёт
STATUS: done | blocked | needs-api
FILES: <изменённые файлы>
TESTS: Game.Materials.FragmentBound+Game.Materials.TerrainUntouched+Game.Materials.FractureThreshold+Game.Materials.BrittlenessTemperature
NOTE: ≤1 строка (что заставило ломаться / какая гипотеза доказана)