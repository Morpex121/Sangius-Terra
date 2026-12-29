# Спека C / D1c — вариант A (VoronoiFracture) ФАТАЛЕН: цепочка B→C

Ты — одноразовая подсессия, один гейт (продолжение D1b с новым evidence).
Пишешь код своей зоны. НЕ собираешь, НЕ коммитишь, НЕ гоняешь тесты, НЕ запускаешь
редактор, НЕ сканируй репо.

## Зона владения
C:\Users\Hasee\Desktop\projekt\Game\Game\Source\Game\Materials\FractureGCTests.cpp
(и FractureGC.h/.cpp только если докажешь необходимость). Помощники FractureGC*.

## Новое evidence (run-20261121-170153, Tests-20261121-170153.log:2663-2678)
Вариант A НЕ «не даёт иерархию» — он УБИВАЕТ ПРОЦЕСС: fatal assert
«Index>=0 && Index<NumBits» (BitArray.h:1481) внутри UnrealEditor-FractureEngine.dll.
Callstack: FractureGCTest::FractureGCBuildVariantA() FractureGCTests.cpp:98 ←
FractureGCMakeHierarchicalGC() :193 ← FFractureGCThresholdTest::RunTest() :325.
Краш остановил ВЕСЬ прогон (Physics/UI тесты не доехали). Runtime-цепочка A→B→C
не переживает check() — фатальный assert нельзя поймать измерением Parent/Children.
World-context фикс D1b СРАБОТАЛ (мир FractureGCWorld_Threshold_309 создан, краш позже).

## Читать разрешено
- Materials\FractureGCTests.cpp (свой) — текущая цепочка вариантов
- ОБА скилла: C:\Users\Hasee\Desktop\projekt\Game\.qwen\skills\ue-gc-authoring-58.md,
  ue-gc-hierarchy-58.md; скилл фикстур ue-test-fixture-idioms.md (там же)
- Materials\MaterialProfile.h, MaterialStateComponent.h (read-only)

## Задача
1. Вариант A ОТКЛЮЧИТЬ в цепочке (код оставить, комментарий с evidence
   run-20261121-170153: fatal BitArray assert в FractureEngine). Цепочка: B→C.
   НЕ исследовать, почему A падает — это отдельный RESEARCH-гейт, не твой.
2. Вариант B (ручные дочерние AppendGeometry) — первый кандидат. Если B тоже
   фатально крашится (докажешь по коду, что вызов небезопасен, или прогон покажет) —
   вариант C (raw Level/Parent/Children). Два провала ОДНОГО варианта — следующий.
3. Сохранить: world-context идиом D1b, cap=32 на РЕАЛЬНЫХ обломках
   (ApplyExternalStrain/CrumbleCluster, IsRootBroken), terrain не трогается,
   4 гейта без ослабления assert'ов: Game.Materials.FractureThreshold /
   BrittlenessTemperature / FragmentBound / TerrainUntouched.
4. Если B и C оба не дают иерархии/обломков — STATUS: blocked + что установлено
   по каждому (evidence для RESEARCH, не провал гейта).

## Правила
- НЕ читай CANON.md, MASTER-PLAN.md, STATUS.md, docs/ (кроме этой спеки).
- НЕ трогай Runes/*, Levels/*, Physics/*, Data/*, MaterialProfile.*, Build.cs.
- Правки >10 КБ — только safe_replace.ps1 (C:\Users\Hasee\Desktop\projekt\Game\tools\ue\safe_replace.ps1),
  многострочные якоря — через временный .ps1-файл. Массовые regex запрещены.
- Стоп-лосс: 5 запросов (+3 один раз). Отчёт ровно 4 строки, код в чат не выводить.

## Отчёт
STATUS: done | blocked | needs-api
FILES: <изменённые файлы>
TESTS: Game.Materials.FractureThreshold+Game.Materials.BrittlenessTemperature+Game.Materials.FragmentBound+Game.Materials.TerrainUntouched
NOTE: ≤1 строка (какой вариант оставлен первым / что не подтверждено)