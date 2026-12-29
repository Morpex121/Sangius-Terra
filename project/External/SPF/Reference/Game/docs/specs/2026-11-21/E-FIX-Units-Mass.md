# Спека E / FIX-Units-Mass — A3 Units×3 + A4 GraniteCube: тела не симулируются?

Ты — одноразовая подсессия, один гейт-фикс. Пишешь код своей зоны. НЕ собираешь,
НЕ коммитишь, НЕ гоняешь тесты, НЕ запускаешь редактор, НЕ сканируй репо.

## Зона владения
C:\Users\Hasee\Desktop\projekt\Game\Game\Source\Game\Physics\PhysicsUnitsTests.cpp,
Physics\PhysicsMassInertiaTests.cpp. Помощники с префиксом PhysicsUnits*/PhysicsMass*.

## Evidence (run-20261121-175213, index.json + Tests-20261121-175213.log)
- Units.Work FAIL: «v = 1 m/s = 100 cm/s after 10 N on 1 kg for 0.1 s» false
  (PhysicsUnitsTests.cpp:108), «Displacement 10 cm» false (:110), «Work is 1 J» false (:116).
- Units.KineticEnergy FAIL: «Velocity preserved after step» false (:149).
- Units.ImpulseScale FAIL: «dv = 100 cm/s (1e-6 rel)» false (:179), «dv = 1 m/s in SI» false (:180).
- Mass.GraniteCube FAIL: «Mass is 2700 kg from geometry x density, no override (1%)»
  false (PhysicsMassInertiaTests.cpp:127).
- ПОДСКАЗКА: в том же прогоне AsyncTickStable (Success)警告: «У StaticMeshComponent0
  Cube должна быть включена функция 'Симулировать физику', если необходимо GetMass».
  Общий корень-кандидат: тела в фикстурах A3/A4 НЕ simulating physics → сила/импульс
  не меняют скорость, масса не считается из геометрии. Inertia.Sphere/Box и COM.Offset
  в том же прогоне SUCCESS — их фикстуры рабочие, сравни с ними.
- Все 4 мира: «CleanupWorld ... missing call to EndPlay» — добавь EndPlay в Shutdown
  (идиом скилла; FIX-COM уже сделал это для своей фикстуры — не сломай).

## Задача
1. Проверь харнесс по скиллу (пп.1,2,5,7,8) ПРЕЖДЕ production: SetSimulatePhysics(true)
   до шага, scene-frame идиом (SetUpForFrame+StartFrame+WaitPhysScenes+EndFrame),
   ++GFrameCounter, dt=0.1, масса назначена/выведена ДО приложения силы.
2. GraniteCube: масса из геометрии × плотность (A4: UpdateMassProperties,
   PhysicalMaterial_density CSV кг/м³ → Chaos кг/см³ фактор 1e6). Проверь, что
   плотность 2700 кг/м³ реально попадает в BodyInstance (PhysicalMaterial ассет или
   SetDensityOverride — что доказанно работает в 5.8, по заголовкам точечно).
3. Assert'ы НЕ ослаблять: 1 Дж, 0.5 Дж, 100 кг·см/с, 2700 кг, 1% / 1e-6 — канонические
   величины стыка SI↔Chaos (канон LOG-20). Если докажешь, что тест закрепляет дефект
   (неверная аналитика) — правь оба, NOTE «тест изменён, закреплял дефект».
4. Production вне зоны (UMaterialData и т.п.) → needs-api, не править.

## Читать разрешено
- Physics\PhysicsMassInertiaTests.cpp, PhysicsUnitsTests.cpp (свои),
  PhysicsAsyncTickTests.cpp (read-only, рабочий референс scene-frame)
- Data\MaterialData.h (read-only, PhysicalMaterial), Materials\MaterialProfile.h (read-only)
- Скилл фикстур (ОБЯЗАТЕЛЬНО): C:\Users\Hasee\Desktop\projekt\Game\.qwen\skills\ue-test-fixture-idioms.md
- Публичные заголовки PrimitiveComponent/BodyInstance/PhysicsSettings — точечно.

## Правила
- НЕ читай CANON.md, MASTER-PLAN.md, STATUS.md, docs/ (кроме этой спеки).
- НЕ трогай Runes/*, Magic/*, Materials/*, Data/*, Physics/EM*, UI/*, конфиг.
- Правки >10 КБ — safe_replace.ps1 (C:\Users\Hasee\Desktop\projekt\Game\tools\ue\safe_replace.ps1),
  многострочные якоря — временный .ps1. Массовые regex запрещены. using namespace — внутри функции.
- Стоп-лосс: 5 запросов (+3 один раз). Отчёт ровно 4 строки, код в чат не выводить.

## Отчёт
STATUS: done | blocked | needs-api
FILES: <изменённые файлы>
TESTS: Game.Physics.Units.Work+Game.Physics.Units.KineticEnergy+Game.Physics.Units.ImpulseScale+Game.Physics.Mass.GraniteCube
NOTE: ≤1 строка (доказанный корень; замеренные масса/работа/импульс если получены)