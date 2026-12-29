# Спека E / FIX-EM — краш ContactGraphCurrent (Buoyancy.dll) + ChargeRelaxation Δ=0.1

Ты — одноразовая подсессия, один гейт-фикс. Пишешь код своей зоны. НЕ собираешь,
НЕ коммитишь, НЕ гоняешь тесты, НЕ запускаешь редактор, НЕ сканируй репо.

## Зона владения
C:\Users\Hasee\Desktop\projekt\Game\Game\Source\Game\Physics\EMNetworkSubsystem.h/.cpp,
Physics\EMNetworkTests.cpp. Помощники с префиксом EMNetwork*.

## Evidence (run-20261121-172529, Tests-20261121-172529.log)
1. КРАШ (log:2686-2699): Game.Physics.EM.ContactGraphCurrent, TickWorld
   (EMNetworkTests.cpp:312) → World->Tick → EXCEPTION_ACCESS_VIOLATION reading
   0xffffffffffffffff внутри **UnrealEditor-Buoyancy.dll** (4 фрейма), затем Engine.dll.
   Фикстура спавнит 4 StaticMeshActor (лог PIE warning: SetStaticMesh при статичной
   мобильности). Зелёные FI1/FI2/FI3 (MaterialContactGraphTests) тикают миры БЕЗ краша —
   сравни свою фикстуру с их идиомом. Гипотезы (по очереди, 2 попытки макс на каждую):
   (а) фикстура включает что-то, чего нет в зелёной (буянси-компонент/water volume/
   физика на статичных телах); (б) миру не хватает идиома из скилла (scene-frame,
   world-context, NotifyBeginPlay); (в) Buoyancy-плагин тикает подсистему на мире
   без валидного physics body setup. Если корень — конфиг плагина (чужая зона) →
   STATUS: needs-api с точной формулировкой, НЕ правь конфиг сам.
2. FAIL (log:2669): Game.Physics.EM.ChargeRelaxation — ожидалось steady-state
   0.158198, получено 0.058198 (EMNetworkTests.cpp:246), разница РОВНО 0.1.
   Докажи, кто неправ: аналитика теста или модель τ=ε/σ (модель канонична:
   dQ/dt = I − Q/τ, steady-state Q = I·τ). Если тест закрепляет дефект — правь ОБА
   и пиши в NOTE «тест изменён, закреплял дефект» (LOG-36 п.1). Assert НЕ ослаблять:
   допуск 1e-3 остаётся, меняется только доказанно неверная величина.

## Читать разрешено
- Materials\MaterialContactGraphTests.cpp (read-only, зелёный референс фикстуры)
- Materials\ThermalPropagationSubsystem.h, MaterialStateComponent.h, MaterialProfile.h (read-only)
- Скилл фикстур (ОБЯЗАТЕЛЬНО): C:\Users\Hasee\Desktop\projekt\Game\.qwen\skills\ue-test-fixture-idioms.md
- Публичные заголовки Buoyancy-плагина — ТОЛЬКО если гипотеза (в), точечно, ≤2 файлов.

## Правила
- НЕ читай CANON.md, MASTER-PLAN.md, STATUS.md, docs/ (кроме этой спеки).
- НЕ трогай Runes/*, Magic/*, Materials/*, Data/*, конфиг, .uproject, другие Physics-файлы.
- Правки >10 КБ — safe_replace.ps1 (C:\Users\Hasee\Desktop\projekt\Game\tools\ue\safe_replace.ps1),
  многострочные якоря — временный .ps1. Массовые regex запрещены. using namespace — внутри функции.
- Стоп-лосс: 5 запросов (+3 один раз). Отчёт ровно 4 строки, код в чат не выводить.

## Отчёт
STATUS: done | blocked | needs-api
FILES: <изменённые файлы>
TESTS: Game.Physics.EM.ContactGraphCurrent+Game.Physics.EM.ChargeRelaxation+Game.Physics.EM.SeriesCircuit+Game.Physics.EM.ParallelCircuit+Game.Physics.EM.NodeConservation+Game.Physics.EM.PhaseConductivity+Game.Physics.EM.HumidityConductivity
NOTE: ≤1 строка (корень краша; кто был неправ в relaxation)