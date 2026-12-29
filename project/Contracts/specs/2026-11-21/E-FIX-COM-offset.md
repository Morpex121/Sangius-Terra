# Спека E / FIX-COM — Game.Physics.COM.Offset: welded mass ≠ 2 кг

Ты — одноразовая подсессия, один гейт-фикс. Пишешь код своей зоны. НЕ собираешь,
НЕ коммитишь, НЕ гоняешь тесты, НЕ запускаешь редактор, НЕ сканируй репо.

## Зона владения
C:\Users\Hasee\Desktop\projekt\Game\Game\Source\Game\Physics\PhysicsMassInertiaTests.cpp
(и PhysicsMassInertia*.h/.cpp если существуют). Помощники с префиксом PhysicsMass*.

## Evidence (run-20261121-172529, Tests-20261121-172529.log:2660)
Game.Physics.COM.Offset FAIL: «Welded mass is 2 kg» false (PhysicsMassInertiaTests.cpp:223)
и «COM X = +50 cm (1e-3 rel)» false (:225). Лог: «CleanupWorld called on a world that
has begun play, missing call to EndPlay (PhysicsMassCOMWorld)» — фикстура не делает
EndPlay перед cleanup (идиом скилла). Соседние Inertia.Sphere/Box и Mass.GraniteCube
не доехали (краш EM остановил прогон) — их фикстуры проверь на тот же дефект.
Гипотезы по очереди (2 попытки макс): (а) weld не происходит (тела не симулируются /
нет scene-frame идиома / массы не назначены до weld); (б) масса считается из плотности
и объёма, а не назначается (A4: UpdateMassProperties); (в) COM читается до weld.
Прежде чем чинить production — проверь харнесс по скиллу (пп.1,2,5,7,8): CR3 и MAT-C2
оказались ошибками теста, не кода.

## Читать разрешено
- Physics\PhysicsUnitsTests.cpp, PhysicsAsyncTickTests.cpp (read-only, соседи A3/A2)
- Materials\MaterialContactGraphTests.cpp (read-only, зелёный референс world-context)
- Data\MaterialData.h (read-only, PhysicalMaterial)
- Скилл фикстур (ОБЯЗАТЕЛЬНО): C:\Users\Hasee\Desktop\projekt\Game\.qwen\skills\ue-test-fixture-idioms.md
- Публичные заголовки PrimitiveComponent/BodyInstance — точечно по необходимости.

## Правила
- НЕ читай CANON.md, MASTER-PLAN.md, STATUS.md, docs/ (кроме этой спеки).
- НЕ трогай Runes/*, Magic/*, Materials/*, Data/*, Physics/EM*, конфиг.
- Production-код вне зоны (например UMaterialData) → STATUS: needs-api, не править.
- Правки >10 КБ — safe_replace.ps1 (C:\Users\Hasee\Desktop\projekt\Game\tools\ue\safe_replace.ps1),
  многострочные якоря — временный .ps1. Массовые regex запрещены.
- Assert'ы НЕ ослаблять (2 кг, +50 см, 1e-3 — канонические величины A4).
- Стоп-лосс: 5 запросов (+3 один раз). Отчёт ровно 4 строки, код в чат не выводить.

## Отчёт
STATUS: done | blocked | needs-api
FILES: <изменённые файлы>
TESTS: Game.Physics.COM.Offset+Game.Physics.Inertia.Sphere+Game.Physics.Inertia.Box+Game.Physics.Mass.GraniteCube
NOTE: ≤1 строка (доказанный корень: тест или production)