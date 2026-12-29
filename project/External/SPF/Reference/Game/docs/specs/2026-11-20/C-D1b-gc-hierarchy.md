# Спека C / D1b — GC-разрушение: иерархия кластеров по рецепту RESEARCH

Ты — одноразовая подсессия, один гейт (продолжение D1 с новым evidence; прежняя
подсессия D1 умерла по стоп-лоссу, ты — новая). Пишешь код и тесты своей зоны.
НЕ собираешь, НЕ коммитишь, НЕ гоняешь тесты, НЕ запускаешь редактор, НЕ сканируй репо.

## Зона владения (писать ТОЛЬКО здесь)
C:\Users\Hasee\Desktop\projekt\Game\Game\Source\Game\Materials\Fracture*
(FractureGC.h/.cpp, FractureGCTests.cpp — существующие файлы D1, теперь твои).
Помощники с префиксом FractureGC*.

## Читать разрешено
- ОБА скилла (ОБЯЗАТЕЛЬНО перед кодом):
  C:\Users\Hasee\Desktop\projekt\Game\.qwen\skills\ue-gc-authoring-58.md
  C:\Users\Hasee\Desktop\projekt\Game\.qwen\skills\ue-gc-hierarchy-58.md (§5 рецепт A→B→C, §6 не подтверждено)
- Скилл фикстур: C:\Users\Hasee\Desktop\projekt\Game\.qwen\skills\ue-test-fixture-idioms.md
- Materials\MaterialProfile.h, Materials\MaterialStateComponent.h (read-only)
- Публичные заголовки движка FractureEngine/GeometryCollectionEngine — точечно по скиллу.

## Правила
- НЕ читай CANON.md, MASTER-PLAN.md, STATUS.md, docs/ (кроме этой спеки).
- НЕ трогай чужие файлы (Runes/*, Levels/*, Physics/*, Data/*, MaterialProfile.* —
  D5 только что менял MaterialProfile, он зафиксирован snapshot'ом).
- Правки >10 КБ — только safe_replace.ps1 (C:\Users\Hasee\Desktop\projekt\Game\tools\ue\safe_replace.ps1).
  Массовые regex запрещены. using namespace — только внутри функции.
- Стоп-лосс: 5 запросов (+3 один раз от основной). Варианты A/B/C рецепта — разные
  подходы, не blind-retry; два провала ОДНОГО варианта — переход к следующему.
- Assert'ы 4 гейтов НЕ ослаблять. Отчёт ровно 4 строки, код в чат не выводить.

## Контекст (доказано D1 + два RESEARCH)
- Модель FractureGC и 4 теста написаны D1: transient GC (NewObject + AppendStaticMesh +
  InitializeMaterials + PrepareForSimulation), SetRestCollection, флаги EditorContext|EngineFilter.
- ПРОБЛЕМА D1: AppendStaticMesh даёт один целый кластер без иерархии (parent index нет);
  CrumbleCluster/ApplyExternalStrain ломать нечего.
- RESEARCH-hierarchy нашёл: FFractureEngineFracturing (модуль FractureEngine, runtime):
  VoronoiFracture (VoronoiFracture:95), PlaneCutter (:118), SliceCutter (:146);
  ручные AppendGeometry (GeometryCollection.h:182, GeometryCollectionObject.h:434);
  raw-конструктор иерархии Level/Parent/Children (GeometryCollection.h:163–172).
- НЕ ПОДТВЕРЖДЕНО: создаёт ли VoronoiFracture/AppendGeometry реальную иерархию уровней.
  Проверяется ТОЛЬКО поведением в прогоне (основная сессия), не чтением реализаций.
- Конфиг: оркестратор добавит FractureEngine в Build.cs перед следующей сборкой
  (проверь наличие зависимости чтением Game.Build.cs; если нет — NOTE, сам не правь).

## Задача
0. КРИТИЧНО (доказанный краш run-20261120-172930): fixture FractureGCTests создаёт мир
   БЕЗ world context — StepWorld (:52) падает «WorldContext requested with invalid
   context object» (check(false) UnrealEngine.cpp:16989). Добавь идиом зелёного референса
   MaterialContactGraphTests.cpp:38-44: GEngine->CreateNewWorldContext(EWorldType::Game)
   + Context.SetCurrentWorld(World); в Shutdown — GEngine->DestroyWorldContext.
   Без этого тесты не прогонятся вообще.
1. По рецепту §5 скилла ue-gc-hierarchy-58.md построить в тестах GC с иерархией
   (>=2 уровня, >=4 куска): вариант A (VoronoiFracture) → если не работает, B (ручные
   дочерние через AppendGeometry) → C (raw Level/Parent/Children).
2. Сохранить модель FractureGC (порог из данных при T, cap=32, terrain не трогается)
   и 4 гейта: Game.Materials.FractureThreshold / BrittlenessTemperature / FragmentBound /
   TerrainUntouched. FragmentBound должен проверять cap на РЕАЛЬНЫХ обломках
   (ApplyExternalStrain/CrumbleCluster), не на умеозрительных числах.
3. Если все три варианта не дают иерархии/обломков — STATUS: blocked + что установлено
   по каждому варианту (это evidence для следующего RESEARCH, не провал гейта).

## Отчёт (ровно 4 строки)
STATUS: done | blocked | needs-api
FILES: <изменённые файлы>
TESTS: <точные имена тестов через +>
NOTE: ≤1 строка (какой вариант сработал / что не подтверждено)