# Спека E / A4 — масса и инерция из геометрии, не назначением

Ты — одноразовая подсессия, один гейт. Пишешь код и тесты своей зоны. НЕ собираешь,
НЕ коммитишь, НЕ гоняешь тесты, НЕ запускаешь редактор, НЕ сканируй репо.

## Зона владения (писать ТОЛЬКО здесь)
C:\Users\Hasee\Desktop\projekt\Game\Game\Source\Game\Physics\PhysicsMassInertiaTests.cpp (новый).
Помощники с префиксом PhysicsMass*. Другой файл Physics\PhysicsUnitsTests.cpp — чужой
(готовый гейт A3), НЕ трогать. Physics\EM* — чужая зона C1, НЕ трогать.

## Читать разрешено (read-only)
- Materials\RunePhysicalMaterial.h, Materials\MaterialProfile.h (density, PhysicalMaterial)
- Data\MaterialData.h (UMaterialData.PhysicalMaterial)
- Публичные заголовки движка для сигнатур API (FBodyInstance, UPhysicalMaterial,
  UPrimitiveComponent::GetCenterOfMass/GetMassProperties) — точечно, без исследования внутренностей.
- Скилл фикстур (ОБЯЗАТЕЛЬНО перед тестами):
  C:\Users\Hasee\Desktop\projekt\Game\.qwen\skills\ue-test-fixture-idioms.md
- Образец харнесса: Physics\PhysicsUnitsTests.cpp (read-only, структура PhysicsUnitsScene —
  переиспользуй паттерн, но имена своих помощников делай с префиксом PhysicsMass*).

## Правила
- НЕ читай CANON.md, MASTER-PLAN.md, STATUS.md, docs/ (кроме этой спеки).
- Чужой файл не править → STATUS: needs-api. Production-обвязку
  UMaterialData.PhysicalMaterial → FBodyInstance в Materials/* НЕ делать (чужая зона) —
  если её нет, тестировать движковый шов UPhysicalMaterial → FBodyInstance.UpdateMassProperties,
  а обвязку записать в NOTE как долг.
- Правки >10 КБ — только safe_replace.ps1 (C:\Users\Hasee\Desktop\projekt\Game\tools\ue\safe_replace.ps1).
  using namespace — только внутри функции.
- Стоп-лосс: 5 запросов (+3 один раз от основной). Исследование внутри гейта запрещено.
- Assert'ы не ослаблять. Отчёт ровно 4 строки, код в чат не выводить.

## Контекст (единицы, канон учтён)
Плотность CSV кг/м³ → Chaos кг/см³: фактор 1e6 (2700 кг/м³ = 2.7e-3 кг/см³).
UPhysicalMaterial.Density в UE — г/см³ (2700 кг/м³ = 2.7 г/см³). Документировать в шапке теста.
Инерция Chaos — кг·см²; 1 кг·м² = 1e4 кг·см². Ассерты в SI с пересчётом.
Гравитация дефолт -980 см/с² не менять; в тестах можно выключать для чистоты замера.

## Тесты (написать, основной прогонит сам)
1. Game.Physics.Mass.GraniteCube — куб 1 м³ (ребро 100 см), UPhysicalMaterial Density 2.7 г/см³,
   БЕЗ mass override: масса из геометрии × плотность = 2700 кг (допуск 1%).
   UpdateMassProperties() после назначения материала.
2. Game.Physics.Inertia.Sphere — сфера r=0.5 м (50 см), m=1 кг (override допустим, масса известна):
   I = 2/5·m·r² = 0.1 кг·м² = 1000 кг·см² (допуск 1%). Диагональ тензора инерции.
3. Game.Physics.Inertia.Box — бокс a=2 м, b=1 м, c=1 м, m=1 кг:
   I_z = m(a²+b²)/12 = 0.41667 кг·м² (допуск 1%). Проверить соответствующую диагональ.
4. Game.Physics.COM.Offset — составное тело: два сварных куба по 1 кг, второй смещён
   на +100 см по X → центр масс на +50 см по X (допуск 1e-3 отн.). GetCenterOfMass().
Фикстуры: скилл целиком (scene-frame, ++GFrameCounter, dt=0.1, root-компонент,
уникальные имена миров, NotifyBeginPlay). Меши: /Engine/BasicShapes/Cube, Sphere.

## Отчёт (ровно 4 строки)
STATUS: done | blocked | needs-api
FILES: <изменённые файлы>
TESTS: <точные имена тестов через +>
NOTE: ≤1 строка (долг обвязки UMaterialData.PhysicalMaterial, если отсутствует)